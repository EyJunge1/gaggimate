import { activeMachineId } from '../../app/machines.js';
import { useProfileDraft } from './useProfileDraft.js';
import { useLocation, useRoute } from 'preact-iso';
import { useContext } from 'preact/hooks';
import {
  CategoryScale,
  Chart,
  Filler,
  Legend,
  LinearScale,
  LineController,
  LineElement,
  PointElement,
  TimeScale,
} from 'chart.js';
import { ProfileTypeSelection } from './ProfileTypeSelection.jsx';
import { StandardProfileForm } from './StandardProfileForm.jsx';
import { ApiServiceContext, machine } from '../../services/ApiService.js';
import { useProfileList } from '../../services/hooks.js';
import { computed } from '@preact/signals';
import { Spinner } from '../../components/Spinner.jsx';
import { ExtendedProfileForm } from './ExtendedProfileForm.jsx';
import { Trans, useLingui } from '@lingui/react/macro';

Chart.register(
  LineController,
  TimeScale,
  LinearScale,
  CategoryScale,
  PointElement,
  LineElement,
  Filler,
  Legend,
);

const connected = computed(() => machine.value.connected);
const pressureAvailable = computed(() => machine.value.capabilities.pressure);

function newProfile() {
  return {
    label: 'New Profile',
    description: '',
    temperature: 93,
    phases: [
      {
        name: 'Pump',
        phase: 'preinfusion',
        valve: 1,
        pump: 100,
        duration: 3,
        transition: {
          type: 'instant',
          duration: 0,
          adaptive: true,
        },
        targets: [],
      },
      {
        name: 'Bloom',
        phase: 'preinfusion',
        valve: 1,
        pump: 0,
        duration: 5,
        transition: {
          type: 'instant',
          duration: 0,
          adaptive: true,
        },
        targets: [],
      },
      {
        name: 'Pump',
        phase: 'brew',
        valve: 1,
        pump: 100,
        duration: 20,
        targets: [
          {
            type: 'volumetric',
            value: 36,
          },
        ],
        transition: {
          type: 'instant',
          duration: 0,
          adaptive: true,
        },
      },
    ],
  };
}
export function ProfileEdit() {
  const {
    params: { id },
  } = useRoute();
  return <ProfileEditor key={JSON.stringify([activeMachineId.value, id])} id={id} />;
}
function ProfileEditor({ id }) {
  const { t } = useLingui();
  const apiService = useContext(ApiServiceContext);
  const { invalidate: invalidateProfiles } = useProfileList();
  const location = useLocation();
  const { data, setData, saving, loading, error, saveError, retry, onSave } = useProfileDraft(
    id,
    connected.value,
    apiService,
    newProfile,
    invalidateProfiles,
    () => location.route('/profiles'),
  );
  const onConvert = () => setData({ ...data, type: 'pro' });
  const message = saveError instanceof RangeError ? t`Profile is too large.` : saveError?.message;
  const alert = error && (
    <div role='alert' className='alert alert-error mb-4'>
      {message
        ? t`Save failed: ${message}`
        : error === 'save'
          ? t`Could not save profile.`
          : t`Could not load profile.`}
      <button
        className='btn'
        onClick={error === 'save' ? () => onSave(data) : retry}
        disabled={saving}
      >
        <Trans>Retry</Trans>
      </button>
    </div>
  );
  if (!data && error) return alert;
  const label = data?.label;

  if (loading && !data) {
    return (
      <div className='flex w-full flex-row items-center justify-center py-16'>
        <Spinner size={8} />
      </div>
    );
  }

  return (
    <>
      {alert}
      <div className='mb-4 flex flex-row items-center gap-2'>
        <h2 className='flex-grow text-2xl font-bold sm:text-3xl'>
          {id === 'new' ? t`Create Profile` : t`Edit ${label}`}
        </h2>
        {data?.type === 'standard' && pressureAvailable.value && (
          <button
            onClick={() => onConvert()}
            className='btn'
            title={t`Convert to Pro`}
            aria-label={t`Convert to Pro`}
          >
            <Trans>Convert to Pro</Trans>
          </button>
        )}
      </div>

      {!data?.type && <ProfileTypeSelection onSelect={type => setData({ ...data, type })} />}
      {data?.type === 'standard' && (
        <StandardProfileForm
          data={data}
          onChange={setData}
          onSave={onSave}
          saving={saving}
          pressureAvailable={pressureAvailable.value}
        />
      )}
      {data?.type === 'pro' && (
        <ExtendedProfileForm
          data={data}
          onChange={setData}
          onSave={onSave}
          saving={saving}
          pressureAvailable={pressureAvailable.value}
        />
      )}
    </>
  );
}
